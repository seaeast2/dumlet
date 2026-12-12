
class Vector3 {
    float x, y, z;
    
    //Vector3() {}
    
    Vector3(float x, float y, float z ) {
        this.x = x;
        this.y = y;
        this.z = z;
        printf("Vector3 Created\n");
    }
    
    ~Vector3() {
        printf("Vector3 Destroyed\n");
    }
    
    
    Vector3 Sum(Vector3 v) {
        return new Vector3(x + v.x, y + v.y, z + v.z);
    }
    
    Vector3 Mul(Vector3 v) {
        return new Vector3(x * v.x, y * v.y, z * v.z);
    }
    
    Vector3 Div(Vector3 v) {
        return new Vector3(x / v.x, y / v.y, z / v.z);
    }
    
};


